/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#ifndef MuscleCloneable_h
#define MuscleCloneable_h

#include "support/MuscleSupport.h"

#include <typeinfo>

#ifndef MUSCLE_AVOID_CPLUSPLUS11
# include <type_traits>
# include <typeindex>
#endif

namespace muscle {

/** An interface that can be inherited by any class that wants to provide a Clone()
  * method that will return a copy of itself.
  */
class Cloneable
{
public:
   /** Default constructor.  */
   Cloneable() {/* empty */}

   /** Virtual destructor, to keep C++ honest.  Don't remove this unless you like crashing */
   virtual ~Cloneable() {/* empty */}

   /** Wrapper function that calls CloneImp() and verifies that the returned value is of the correct type.
     * @returns a pointer to a newly-allocated copy of this object on success, or NULL on failure (out of memory?)
     */
   MUSCLE_NODISCARD Cloneable * Clone() const
   {
      Cloneable * ret = CloneImp();
#ifndef MUSCLE_AVOID_CPLUSPLUS11
      if ((ret)&&(std::type_index(typeid(*ret)) != std::type_index(typeid(*this))))
      {
         LogTime(MUSCLE_LOG_CRITICALERROR, "Class [%s]'s CloneImp() method erroneously returned an object of type [%s], check to see if it forgot to include a DECLARE_STANDARD_CLONE_METHOD() invocation!\n", typeid(*this).name(), typeid(*ret).name());
         delete ret;  // avoid a potential memory-leak report
         MCRASH("Clone() detected a malformed Cloneable subclass-implementation");
      }
#endif
      return ret;
   }

protected:
   /** Should be implemented by the inheriting concrete class to return a freshly allocated copy of itself. */
   MUSCLE_NODISCARD virtual Cloneable * CloneImp() const = 0;
};

/** This macro declares a "virtual Cloneable * CloneImp() const" method that performs the
  * standard/basic CloneImp() implementation:  Allocates a duplicate of this object on the
  * heap, using the copy constructor, and returns it.  The macro allows us to avoid the
  * tedious and error-prone re-entering of the same few lines of code for every Cloneable
  * class.  (If there was a way to automate this using templates, I'd use that instead,
  * but I haven't seen a reasonable way to do that yet)
  */
#define DECLARE_STANDARD_CLONE_METHOD(class_name)        \
   MUSCLE_NODISCARD virtual Cloneable * CloneImp() const \
   {                                                     \
      return new class_name(*this);                      \
   }                                                     \
   MUSCLE_ABSORB_SEMICOLON

#ifdef MUSCLE_AVOID_CPLUSPLUS11

/**
  * Returns a heap-allocated clone of the passed-in object.
  * @param item an item to call Clone() on if possible
  * @returns a heap-allocated copy of (item) on success, or NULL on failure.
  * @note This is an old-style (pre-C++11) implementation of CloneObject() that
  *       relies on dynamic_cast<> to determine if the argument inherits
  *       from Cloneable, and if it doesn't, this method will print an error
  *       to stdout and return NULL.  The C++11-aware version (below) is
  *       superior, in that it will do the right thing whether the passed-in
  *       argument derived from Cloneable or not.
  */
template<typename T> MUSCLE_NODISCARD T * CloneObject(const T & item)
{
   const Cloneable * c = dynamic_cast<const Cloneable *>(&item);
   if (c)
   {
      Cloneable * optClone = c->Clone();

      T * ret = dynamic_cast<T *>(optClone);  // using dynamic_cast rather than static_cast so virtual inheritance can be supported
      if (ret) return ret;
      else
      {
         printf("muscle::CloneObject:  Cloned object wasn't of the correct type [%s], dropping it!\n", typeid(T).name());
         delete optClone;
      }
   }
   else printf("muscle::CloneObject:  Can't clone an object of type [%s] without C++11 support, since it doesn't derive from muscle::Cloneable!\n", typeid(item).name());

   return NULL;
}

#else

namespace muscle_private {

template<typename T> T * CopyConstruct(const T & item, std::true_type) {return new T(item);}
template<typename T> T * CopyConstruct(const T & item, std::false_type)
{
   printf("muscle::CloneObject:  Can't clone object of type [%s] via base type [%s], since it isn't copy-constructible!\n", typeid(item).name(), typeid(T).name());
   return NULL;
}

// Non-polymorphic types:  the static type is the only type there is (and dynamic_cast wouldn't compile)
template<typename T> T * CloneAux(const T & item, std::false_type) {return CopyConstruct(item, typename std::is_copy_constructible<T>::type());}

// Polymorphic types:  look at the object's actual type
template<typename T> T * CloneAux(const T & item, std::true_type)
{
   const Cloneable * c = dynamic_cast<const Cloneable *>(&item);
   if (c)
   {
      Cloneable * clone = c->Clone();
      T * ret = dynamic_cast<T *>(clone);
      if (ret == NULL) delete clone;
      return ret;
   }

   // We check for matching typeids so that we can fail cleanly if necessary rather than silently slice the object
   return (typeid(item) == typeid(T)) ? CopyConstruct(item, typename std::is_copy_constructible<T>::type()) : NULL;
}

}  // end namespace muscle_private

/**
  * Returns a heap-allocated clone of the passed-in object.
  * @param item an item to call Clone() on if possible, or to clone
  *             using the new operator and the object's copy-constructor otherwise.
  * @returns a heap-allocated copy of (item) on success, or NULL on failure.
  */
template<typename T> MUSCLE_NODISCARD T * CloneObject(const T & item)
{
   return muscle_private::CloneAux(item, typename std::is_polymorphic<T>::type());
}

#endif

} // end namespace muscle

#endif
